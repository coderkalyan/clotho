// 10.7, 11.8.4: extension fills every bit of a target wider than 64 bits, also
// with an x sign bit.
module top;
  longint             s;
  longint unsigned    u;
  logic signed [63:0] n;
  logic [99:0]        w;
  initial begin
    s = 64'h8000_0000_0000_0001;
    u = 64'h8000_0000_0000_0001;
    n = {1'bx, 63'b0};
    w = s;
    $display("signed %h", w);
    w = u;
    $display("unsigned %h", w);
    w = n;
    $display("x sign %b %b", w[99:63], w[62:60]);
  end
endmodule
