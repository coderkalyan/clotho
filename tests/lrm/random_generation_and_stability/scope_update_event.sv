// 18.12: the call assigns the variable, so whatever is sensitive to the
// variable, or to an element of an array argument, reacts.
module top;
  int  x, ok;
  int  m [2];
  wire [31:0] y, z;
  bit  woken;

  assign y = x + 1;
  assign z = m[1];

  initial begin
    @(x);
    woken = 1;
  end

  initial begin
    #1;
    ok = std::randomize(x, m) with { x == 8; m[0] == 3; m[1] == 4; };
    #1;
    $display("ok=%0d x=%0d", ok, x);
    $display("continuous assignment: %0d", y);
    $display("event control: %b", woken);
    $display("array element: %0d", z);
  end
endmodule
