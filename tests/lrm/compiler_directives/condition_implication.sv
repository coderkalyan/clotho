// A macro expression may use -> and <-> (22.6, 11.4.7).
`define A
`define B
module t;
  initial begin
    $display("N -> P %0d", `ifdef (N -> P) 1 `else 0 `endif);
    $display("N -> A %0d", `ifdef (N -> A) 1 `else 0 `endif);
    $display("A -> N %0d", `ifdef (A -> N) 1 `else 0 `endif);
    $display("A -> B %0d", `ifdef (A -> B) 1 `else 0 `endif);
    $display("N <-> P %0d", `ifdef (N <-> P) 1 `else 0 `endif);
    $display("N <-> A %0d", `ifdef (N <-> A) 1 `else 0 `endif);
    $display("A <-> N %0d", `ifdef (A <-> N) 1 `else 0 `endif);
    $display("A <-> B %0d", `ifdef (A <-> B) 1 `else 0 `endif);
  end
endmodule
