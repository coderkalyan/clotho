// 11.4.14.1: the operands are converted and appended one after another, so an array is read before a later operand
// changes it, whatever the size of the target is.
module top;
  byte a [2];
  byte q [$], t [$];
  logic [23:0] v;
  function byte change();
    a[0] = 99;
    return 5;
  endfunction
  function byte pop();
    return q.pop_front();
  endfunction
  initial begin
    a = '{1, 2};
    v = {>>{a, change()}};
    $display("%h", v);
    a = '{1, 2};
    t = {>>{a, change()}};
    $display("%0d: %h %h %h", t.size(), t[0], t[1], t[2]);
    q = '{1, 2, 3};
    t = {>>{q, pop()}};
    $display("%0d: %h %h %h %h", t.size(), t[0], t[1], t[2], t[3]);
  end
endmodule
