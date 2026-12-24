// 10.7: truncation discards the most significant bits, whatever the direction of
// the target's range, and can change the sign. The values are those of the
// clause's examples.
module top;
  logic        [5:0] a;
  logic signed [4:0] b;
  logic        [0:5] ra;
  logic signed [0:4] rb, rc;
  logic signed [7:0] s;
  logic signed [5:0] d;
  initial begin
    a = 8'hff;
    b = 8'hff;
    $display("example 1: %h %h", a, b);
    ra = 8'sh8f;
    rb = 8'sh8f;
    rc = -113;
    $display("example 2: %h %h %0d", ra, rb, rc);
    s = -113;
    d = s;
    $display("example 3: %h", d);
  end
endmodule
