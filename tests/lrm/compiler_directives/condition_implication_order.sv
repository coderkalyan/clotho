// In a macro expression -> and <-> have one precedence, lower than ||, and
// associate from right to left (22.6, 11.4.7, 11.3.2).
`define A
`define B
module t;
  initial begin
    // (A || N) -> P is 0. A || (N -> P) would be 1.
    $display("%0d", `ifdef (A || N -> P) 1 `else 0 `endif);
    // N -> (P -> Q) is 1. (N -> P) -> Q would be 0.
    $display("%0d", `ifdef (N -> P -> Q) 1 `else 0 `endif);
    // N <-> (A -> B) is 0. (N <-> A) -> B would be 1.
    $display("%0d", `ifdef (N <-> A -> B) 1 `else 0 `endif);
    // N -> (P <-> Q) is 1. (N -> P) <-> Q would be 0.
    $display("%0d", `ifdef (N -> P <-> Q) 1 `else 0 `endif);
  end
endmodule
