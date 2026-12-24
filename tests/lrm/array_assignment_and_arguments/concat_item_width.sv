module top;
  logic [7:0] a;
  logic [7:0] b;
  int r [1];
  initial begin
    a = 8'd200;
    b = 8'd100;
    r = {a + b};
    $display("sum: %0d", r[0]);
    r = {'1};
    $display("unsized one: %0d", r[0]);
    $finish;
  end
endmodule
