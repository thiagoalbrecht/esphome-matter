import asyncio

import esphome.codegen as cg
import pytest
from esphome.core import CORE

from components.matter import endpoints
from components.matter.const import (
    CONF_CLUSTERS,
    CONF_ENDPOINTS,
    CONF_MATTER,
    CONF_WITH_FEATURES,
)


@pytest.mark.parametrize("controller_enabled", [False, True])
def test_unconditional_closure_integrations_have_implementations(
    monkeypatch, controller_enabled
) -> None:
    configured_endpoints = []
    if controller_enabled:
        endpoint = endpoints.Endpoint(
            6,
            {
                CONF_CLUSTERS: {},
                "closure_controller": {CONF_WITH_FEATURES: []},
            },
        )
        endpoint.resolve()
        configured_endpoints.append(endpoint)
    CORE.data[CONF_MATTER] = {CONF_ENDPOINTS: configured_endpoints}
    options = {}
    monkeypatch.setattr(endpoints, "add_idf_sdkconfig_option", options.__setitem__)

    asyncio.run(endpoints.register_endpoints(cg.MockObj("matter", "->"), {}))

    assert options["CONFIG_SUPPORT_CLOSURE_CONTROL_CLUSTER"] is True
    assert options["CONFIG_SUPPORT_CLOSURE_DIMENSION_CLUSTER"] is True
