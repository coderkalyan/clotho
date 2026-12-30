// 11.4.14.4, 11.3.5: a range that changes what was unpacked before it sees the change in what it evaluates next. What is
// assigned in the end is the unpacked value (ruling on 11.4.14.4).
module top;
  class C;
    byte n;
  endclass
  C h, other;
  byte n;
  byte q [$];
  byte a [0:2];
  function automatic int set(output byte value);
    value = 3;
    return 1;
  endfunction
  function automatic void show(string name, byte value);
    $display("%s: %h a %h %h %h", name, value, a[0], a[1], a[2]);
    a = '{default: 0};
  endfunction
  initial begin
    h = new;
    other = h;
    {>>{n, a with [0 +: ((n++ > 0 && n == 3) ? 3 : 1)]}} = 32'h02_A1_A2_A3;
    show("increment", n);
    {>>{h.n, a with [0 +: ((h.n++ > 0 && other.n == 3) ? 3 : 1)]}} = 32'h02_B1_B2_B3;
    show("other handle", h.n);
    {>>{n, a with [0 +: (((n = 3) == 3 && n == 3) ? 3 : 1)]}} = 32'h02_C1_C2_C3;
    show("assignment", n);
    {>>{n, a with [0 +: ((set(n) == 1 && n == 3) ? 3 : 1)]}} = 32'h02_D1_D2_D3;
    show("output argument", n);
    {>>{n, a with [0 +: (((n += 1) == 3 && n == 3) ? 3 : 1)]}} <= 32'h02_E1_E2_E3;
    #1 show("nonblocking", n);
    {>>{n, a with [n++ +: 1], a with [2 -: n]}} = 32'h02_F1_F2_F3;
    show("next range", n);
    q = '{7};
    {>>{q with [1:2], a with [0 +: ((q.pop_back() == 5) ? q.size() : 0)]}} = 32'h04_05_11_12;
    show("queue", q[2]);
  end
endmodule
