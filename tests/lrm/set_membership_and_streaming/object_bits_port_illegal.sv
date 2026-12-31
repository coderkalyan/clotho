// Ruling on 6.21 and 23.3.3: an input port is a continuous assignment, which cannot count the bits of objects.
module sub(input int n);
endmodule
module top;
  class C;
    byte a = 1;
  endclass
  C handles [2];
  sub s(.n($countones(handles)));
endmodule
