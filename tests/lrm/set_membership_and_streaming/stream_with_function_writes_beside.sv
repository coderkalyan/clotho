// 11.4.14.4, 10.4.2: a range is evaluated once, and what a function called in it writes to an element that is not
// unpacked stays, with <<, beside a queue that takes the remaining bits, and under <=.
module top;
  byte hdr [0:3], a [0:1], q [$];
  int calls;
  function automatic int len(byte n);
    hdr[3]++;
    calls++;
    return n;
  endfunction
  function automatic void show(string name);
    $display("%s: calls %0d hdr %h %h %h %h a %h %h", name, calls,
             hdr[0], hdr[1], hdr[2], hdr[3], a[0], a[1]);
  endfunction
  initial begin
    hdr[0] = 1;
    {<<8{hdr with [0:1], a with [0 +: len(hdr[0])]}} = 32'hBB_AA_05_02;
    show("reversed");
    {>>{hdr with [0:1], q, a with [0 +: len(hdr[0])]}} = 40'h02_05_11_CC_DD;
    show("queue");
    $display("q %0d: %h", q.size(), q[0]);
    {>>{hdr with [0:1], a with [0 +: len(hdr[0])]}} <= 32'h02_06_EE_FF;
    show("before update");
    #1 show("after update");
  end
endmodule
