// 11.4.14.4, 7.9.4, 15.4.6: a built-in method in a range that stores into what was unpacked before it. The range sees the
// unpacked value until then, and the stored one afterwards.
module top;
  byte n, a [0:2];
  struct { byte x, key; } st;
  int keys [byte] = '{4: 0, 9: 0};
  mailbox #(byte) box = new;
  function automatic void show(string name, byte value);
    $display("%s: %0d a %p", name, value, a);
    a = '{default: 0};
  endfunction
  initial begin
    {>>{n, a with [0 +: ((keys.first(n) == 1 && n == 4) ? 3 : 1)]}} = 32'h02_07_08_09;
    show("first", n);
    {>>{st.key, a with [0 +: ((keys.last(st.key) == 1 && st.key == 9) ? 3 : 1)]}} = 32'h02_07_08_09;
    show("last", st.key);
    {<<8{n, a with [0 +: ((keys.next(n) == 1 && n == 9) ? 3 : 1)]}} = 32'h09_08_07_05;
    show("next", n);
    {>>{n, a with [0 +: ((keys.prev(n) == 1 && n == 4) ? 3 : 1)]}} <= 32'h05_07_08_09;
    #1 show("prev", n);
    box.put(3);
    {>>{n, a with [0 +: ((box.try_get(n) == 1 && n == 3) ? 3 : 1)]}} = 32'h02_07_08_09;
    show("try_get", n);
  end
endmodule
