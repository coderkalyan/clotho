// 11.4.14.4: the range in a with is evaluated immediately before its array is unpacked, and only then.
module top;
  int calls = 0;
  byte d [];
  byte last;
  function automatic int count();
    calls++;
    return 2;
  endfunction
  initial begin
    {>>{d with [0 +: count()], last}} = 24'h112233;
    $display("size %0d last %h", d.size(), last);
    $display("calls %0d", calls);
  end
endmodule
