// 23.3.3.2: a ref port refers to the variable connected in its own instance. A bit
// written outside through a run-time index and an update made by the instance both
// act on the present value of that one variable.
module add(ref logic [7:0] r, input go, input [7:0] step);
  always @(posedge go) r = r + step;
endmodule

module top;
  logic [7:0] a = 8'h00, b = 8'h0f;
  logic go = 1'b0;
  int i, j;
  add c0(a, go, 8'h01);
  add c1(b, go, 8'h02);

  initial begin
    #1 i = 4;
    j = 0;
    a[i] = 1'b1;
    b[j] = 1'b0;
    #1 $display("bit written: ports %h %h outside %h %h", c0.r, c1.r, a, b);
    go = 1'b1;
    #1 $display("added: ports %h %h outside %h %h", c0.r, c1.r, a, b);
    go = 1'b0;
    i = 1;
    j = 7;
    a[i] = 1'b1;
    b[j] = 1'b1;
    #1 $display("bit written: ports %h %h outside %h %h", c0.r, c1.r, a, b);
    go = 1'b1;
    #1 $display("added: ports %h %h outside %h %h", c0.r, c1.r, a, b);
  end
endmodule
