// In a macro expression ! binds tighter than &&, and && tighter than ||
// (22.6, 11.4.7).
`define A
module t;
  initial begin
    $display("%0d", `ifdef (A || N && P) 1 `else 0 `endif);
    $display("%0d", `ifdef (N && P || A) 1 `else 0 `endif);
    $display("%0d", `ifdef (!N && P) 1 `else 0 `endif);
    $display("%0d", `ifdef ((A || N) && P) 1 `else 0 `endif);
  end
endmodule
