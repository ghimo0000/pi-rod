# Local configuration for pi-rod. Copy it to ~/.config/pi-rod/config.sh and adapt it.
# It stays outside the skill: it says which model to use, not where the server is
# (the address lives in pi's configuration, ~/.pi/agent/models.json).
# With the ${VAR:=value} syntax, a variable already set in the environment takes precedence.

# Model for the lanes, as provider/id (see: pi --list-models)
: "${PI_MODEL:=my-provider/my-model}"

# Reasoning level: off, minimal, low, medium, high, xhigh
: "${PI_THINKING:=high}"

# Maximum minutes per lane turn: past this, the script stops the lane
: "${PI_LIMIT:=45}"

# pi configuration folder, if it isn't the default one (~/.pi/agent)
# : "${PI_AGENT_DIR:=$HOME/.pi/agent}"
