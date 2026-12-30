// Ruling on 11.4.14.4: the body of a function called in a range, and a ref argument, read the old value of an operand
// under <=, with << and after a queue without a range too. What n++ in a range writes is overwritten.
module top;
  byte n;
  byte q [$];
  byte f [0:3];
  function automatic int body();
    return n;
  endfunction
  function automatic int by_ref(ref byte r);
    return r;
  endfunction
  function automatic void clear();
    n = 1;
    f = '{default: 0};
  endfunction
  function automatic void show(string name);
    $display("%s: n %h f %h %h %h %h", name, n, f[0], f[1], f[2], f[3]);
  endfunction
  initial begin
    clear();
    {>>{n, f with [body() +: 1]}} <= 16'h02_A1;
    #1 show("body, nonblocking");
    clear();
    {>>{n, f with [by_ref(n) +: 1]}} <= 16'h02_A2;
    #1 show("ref, nonblocking");
    clear();
    {<<8{n, f with [body() +: 1]}} = 24'hA3_02_55;
    show("body, reversed");
    clear();
    {>>{q, n, f with [body() +: 1]}} = 32'h11_12_02_A4;
    show("body, after a queue");
    $display("q %0d: %h %h", q.size(), q[0], q[1]);
    clear();
    {<<8{n, f with [n++ +: 1]}} = 24'hA5_02_55;
    show("n++, reversed");
  end
endmodule
