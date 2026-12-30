// 13.4.3, 11.4.14.4: a constant function unpacks as it does at run time, also where a range reads what is unpacked
// before its array, a queue takes what is left, or the size is read from a reversed stream.
module top;
  function automatic int after_queue();
    byte n, q [$], a [0:3];
    {>>{n, q, a with [0 +: n]}} = 40'h01_AA_BB_CC_0D;
    return q.size() * 100 + a[0];
  endfunction
  function automatic int position();
    byte i, q [$], a [0:3];
    {>>{q, i, a with [i +: 2]}} = 40'hAA_BB_01_05_06;
    return q.size() * 100 + a[1] * 10 + a[2];
  endfunction
  function automatic int reversed();
    byte n, a [0:3];
    {<<8{n, a with [0 +: n]}} = 24'h0B_0A_02;
    return n * 10000 + a[0] * 100 + a[1];
  endfunction
  function automatic int incremented();
    byte n, a [0:3];
    {>>{n, a with [0 +: n++]}} = 24'h02_0A_0B;
    return n * 100 + a[1];
  endfunction
  localparam int A = after_queue();
  localparam int B = position();
  localparam int C = reversed();
  localparam int D = incremented();
  initial begin
    $display("%0d %0d %0d %0d", A, B, C, D);
    $display("%0d %0d %0d %0d", after_queue(), position(), reversed(), incremented());
  end
endmodule
