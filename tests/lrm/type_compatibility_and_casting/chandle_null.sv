// A chandle starts as null, compares with null and with chandles, and is false when null.
module top;
  chandle a, b;
  initial begin
    $display("null %b %b %b %b", a == null, a != null, a === null, a !== null);
    $display("pair %b %b %b %b", a == b, a != b, a === b, a !== b);
    if (a) $display("true");
    else $display("false");
    b = a;
    a = null;
    $display("after %b", a == b);
  end
endmodule
