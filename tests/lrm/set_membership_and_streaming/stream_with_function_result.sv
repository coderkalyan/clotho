// 11.4.14.4: the expression before a with can be any one-dimensional unpacked array, not only a variable.
module top;
  typedef byte bytes_t [$];
  byte q [$];
  function automatic bytes_t four();
    bytes_t v;
    v = '{8'h10, 8'h11, 8'h12, 8'h13};
    return v;
  endfunction
  initial begin
    q = {>>{four() with [1:2]}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
