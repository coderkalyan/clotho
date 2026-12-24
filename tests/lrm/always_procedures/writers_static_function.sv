// 9.2.2.2, 13.4.2: two always_comb procedures may call one static function, though
// both then assign its local variables. The one-writer rule covers variables
// declared outside the function. The clause leaves this open; it is a ruling.
module top;
  int a, b, y1, y2;

  function int inc(int x);
    int t;
    t = x + 1;
    return t;
  endfunction

  always_comb y1 = inc(a);
  always_comb y2 = inc(b);

  initial begin
    #1 a = 1;
    #1 b = 2;
    #1 $display("y1=%0d y2=%0d", y1, y2);
  end
endmodule
