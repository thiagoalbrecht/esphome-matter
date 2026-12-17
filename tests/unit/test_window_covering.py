import asyncio

import esphome.codegen as cg
import esphome.config_validation as cv
import pytest
from esphome.components import cover
from esphome.core import CORE, ID

from components.matter.data_model.device_types import DEVICE_TYPES_BY_CONF_KEY
from components.matter.endpoints import ENDPOINT_SCHEMA, Endpoint


@pytest.mark.parametrize(
    ("device_class", "features", "covering_type", "end_product_type"),
    [
        ("blind", ["lift", "tilt"], "kTiltBlindLiftAndTilt", "kInteriorBlind"),
        ("curtain", ["lift"], "kDrapery", "kCentralCurtain"),
        ("shade", ["lift"], "kRollerShade", "kRollerShade"),
        ("shutter", ["lift"], "kShutter", "kRollerShutter"),
        ("awning", ["lift"], "kAwning", "kAwningTerracePatio"),
        ("garage", ["lift"], "kRollerShade", "kUnknown"),
        ("blind", ["tilt"], "kTiltBlindTiltOnly", "kTiltOnlyInteriorBlind"),
        ("blind", ["lift"], "kRollerShade", "kUnknown"),
    ],
)
def test_window_covering_class_codegen(
    device_class, features, covering_type, end_product_type
) -> None:
    config = ENDPOINT_SCHEMA(
        {
            "window_covering": {
                "device_class": device_class,
                "with_features": features,
            }
        }
    )
    endpoint = Endpoint(1, config)
    endpoint.resolve()

    asyncio.run(endpoint.register(cg.MockObj("matter", "->")))

    generated = CORE.cpp_main_section
    constructor = (
        "esp_matter::endpoint::window_covering::config_t device_config_0"
        "{static_cast<uint8_t>(chip::app::Clusters::WindowCovering::"
        f"EndProductType::{end_product_type})}};"
    )
    type_assignment = (
        "device_config_0.window_covering.type = static_cast<uint8_t>("
        f"chip::app::Clusters::WindowCovering::Type::{covering_type});"
    )
    create_endpoint = "esp_matter::endpoint::window_covering::add"
    assert constructor in generated
    assert generated.index(constructor) < generated.index(type_assignment)
    assert generated.index(type_assignment) < generated.index(create_endpoint)
    assert "#include <clusters/WindowCovering/Enums.h>" in endpoint.global_includes


@pytest.mark.parametrize(
    ("device_class", "features"),
    [
        ("blind", ["lift", "tilt"]),
        ("curtain", ["lift"]),
        ("shade", ["lift"]),
        ("shutter", ["lift"]),
        ("awning", ["lift"]),
        ("garage", ["lift"]),
    ],
)
def test_window_covering_class_defaults(device_class, features) -> None:
    schema = DEVICE_TYPES_BY_CONF_KEY["window_covering"].schema()

    config = schema({"device_class": device_class})

    assert config["with_features"] == features


def test_generic_window_covering_preserves_defaults() -> None:
    config = ENDPOINT_SCHEMA({"window_covering": {"with_features": ["lift"]}})
    endpoint = Endpoint(1, config)
    endpoint.resolve()

    asyncio.run(endpoint.register(cg.MockObj("matter", "->")))

    assert (
        "esp_matter::endpoint::window_covering::config_t device_config_0{};"
        in CORE.cpp_main_section
    )
    assert ".window_covering.type =" not in CORE.cpp_main_section


@pytest.mark.parametrize("features", [["tilt"], ["lift", "tilt"]])
def test_lift_only_class_rejects_tilt(features) -> None:
    with pytest.raises(cv.Invalid, match="requires lift without tilt"):
        ENDPOINT_SCHEMA(
            {"window_covering": {"device_class": "awning", "with_features": features}}
        )


def test_unknown_device_class_is_rejected() -> None:
    with pytest.raises(cv.Invalid):
        ENDPOINT_SCHEMA({"window_covering": {"device_class": "invalid"}})


@pytest.mark.parametrize("position_aware", [False, True])
def test_window_covering_registers_cover_mapping(position_aware) -> None:
    cover_id = ID("awning_cover", type=cover.Cover, is_declaration=True)
    cg.Pvariable(cover_id, cg.RawExpression("nullptr"))
    features = ["lift", "position_aware_lift"] if position_aware else ["lift"]
    config = ENDPOINT_SCHEMA(
        {
            "window_covering": {
                "device_class": "awning",
                "cover_id": "awning_cover",
                "with_features": features,
            }
        }
    )
    endpoint = Endpoint(1, config)
    endpoint.resolve()

    asyncio.run(endpoint.register(cg.MockObj("matter", "->")))

    assert "matter->register_cover(awning_cover, 1);" in CORE.cpp_main_section
    assert (
        "window_covering::feature::position_aware_lift::add" in CORE.cpp_main_section
    ) == position_aware


def test_cover_mapping_defaults_to_lift() -> None:
    config = ENDPOINT_SCHEMA({"window_covering": {"cover_id": "awning_cover"}})

    assert config["window_covering"]["with_features"] == ["lift"]


@pytest.mark.parametrize("feature", ["tilt", "position_aware_tilt"])
def test_cover_mapping_rejects_unsupported_tilt(feature) -> None:
    with pytest.raises(cv.Invalid, match="supports lift covers only"):
        ENDPOINT_SCHEMA(
            {
                "window_covering": {
                    "cover_id": "awning_cover",
                    "with_features": ["lift", feature],
                }
            }
        )
