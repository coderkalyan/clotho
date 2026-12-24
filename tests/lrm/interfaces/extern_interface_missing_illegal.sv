// 23.5, 25.3: (.*) as an interface's ports needs an extern declaration to take them from.
interface bus(.*); logic v; endinterface module top; bus i(); endmodule
