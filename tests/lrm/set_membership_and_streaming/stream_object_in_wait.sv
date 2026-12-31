// 9.4.2, 9.4.3: a wait on what a stream, cast or bit count takes from an object ends when a member changes.
class C;
  byte a = 0;
  byte q [$];
  function byte pack(); return a_stream(); endfunction
  function byte a_stream(); byte s [$]; s = {>>{this}}; return s[0]; endfunction
endclass
module top;
  C c;
  C arr [2];
  int woken = 0;
  initial begin
    c = new;
    arr = '{c, null};
    fork
      begin wait ($countones(c) == 1); woken++; end
      begin wait (c.pack() == 1); woken++; end
      begin wait ($countones(arr) == 1); woken++; end
      begin wait (byte'(c) == 1); woken++; end
      begin wait ($bits(c) == 16); $display("size at %0t", $time); end
    join_none
    #1 c.a = 1;
    #1 $display("woken %0d", woken);
    #1 c.q.push_back(0);
    #1 $finish;
  end
endmodule
