// 7.4.6, 11.2.2, 11.4.5: arrays of different sizes can be compared and are not equal; the
// missing elements count neither as 0 nor as unknown. 11.4.5 gives no rule for sizes of
// arrays; the results for extra elements of 0 and x rest on ruling D2.
module test;
  logic [3:0] a[];
  logic [3:0] b[];
  initial begin
    a = new[1];
    b = new[2];
    a[0] = 4'd1;
    b[0] = 4'd1;
    b[1] = 4'd0;
    $display("zero %b %b %b %b", a == b, a != b, b == a, b != a);
    $display("case %b %b", a === b, a !== b);
    b[1] = 4'bxxxx;
    $display("extra x %b %b", a == b, a != b);
    a[0] = 4'bxxxx;
    b[1] = 4'd0;
    $display("common x %b %b", a == b, a != b);
    a.delete();
    b = new[1];
    b[0] = 4'd0;
    $display("empty %b %b", a == b, b == a);
  end
endmodule
