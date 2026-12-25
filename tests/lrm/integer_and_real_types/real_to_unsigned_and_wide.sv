// 6.12.1, 11.8.1, 10.7: a real is rounded to a signed integer for every target,
// also an unsigned one and one wider than 64 bits. 2**70 is 1180591620717411303424.
module top;
  real                r;
  logic         [7:0] v;
  int unsigned        ui;
  longint unsigned    ul;
  logic signed [99:0] w;
  initial begin
    r = -1.5;
    v = r;
    ui = r;
    $display("8 bits, -1.5: %b", v);
    $display("int unsigned, -1.5: %h", ui);
    r = 2.5;
    ul = r;
    w = r;
    $display("longint unsigned, 2.5: %0d", ul);
    $display("100 bits, 2.5: %h", w);
    r = -2.5;
    ul = r;
    w = r;
    $display("longint unsigned, -2.5: %0d", ul);
    $display("100 bits, -2.5: %h", w);
    r = 1180591620717411303424.0;
    w = r;
    $display("100 bits, 2**70: %h", w);
    r = -1180591620717411303424.0;
    w = r;
    $display("100 bits, -(2**70): %h", w);
  end
endmodule
