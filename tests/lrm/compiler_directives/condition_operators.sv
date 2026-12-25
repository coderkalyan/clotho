// In a macro expression an identifier is 1 if the macro is defined and 0 if not,
// and !, && and || are the logical operators (22.6).
`define A
`define B
module t;
  initial begin
    $display("!A %0d", `ifdef (!A) 1 `else 0 `endif);
    $display("!N %0d", `ifdef (!N) 1 `else 0 `endif);
    $display("A && B %0d", `ifdef (A && B) 1 `else 0 `endif);
    $display("A && N %0d", `ifdef (A && N) 1 `else 0 `endif);
    $display("N || A %0d", `ifdef (N || A) 1 `else 0 `endif);
    $display("N || P %0d", `ifdef (N || P) 1 `else 0 `endif);
    $display("!(A && N) %0d", `ifdef (!(A && N)) 1 `else 0 `endif);
  end
endmodule
