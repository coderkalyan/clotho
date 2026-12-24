// 6.5: the members of a structure variable are independent elements: some can
// have continuous assignments while another is assigned in a procedure.
module t;
  struct {
    bit [7:0] A;
    bit [7:0] B;
    byte      C;
  } abc;
  bit sel, clk;

  assign abc.A = 8'h11;
  assign abc.C = sel ? 8'hBE : 8'hEF;
  always @(posedge clk) abc.B <= abc.B + 8'h01;

  initial begin
    #1 clk = 1;
    #1 $display("%h %h %h", abc.A, abc.B, abc.C);
    sel = 1;
    clk = 0;
    #1 clk = 1;
    #1 $display("%h %h %h", abc.A, abc.B, abc.C);
  end
endmodule
