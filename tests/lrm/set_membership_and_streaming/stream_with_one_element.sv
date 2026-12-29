// 11.4.14.4: an array of one element counts as ascending, so [b:b-1] runs backwards and selects
// nothing, in a source and in a target, whether it is a constant or is evaluated at run time.
module top;
  typedef byte queue_t[$];

  function automatic queue_t pack(int k);
    byte f[0:0] = '{8'h11};
    byte n[-1:-1] = '{8'h22};
    queue_t r;
    r = {>>{f with [0:-1], f with [0:0], n with [-1:-2], n with [-1:-1]}};
    return r;
  endfunction

  function automatic logic [31:0] unpack(int k);
    byte f[0:0] = '{8'h11};
    byte n[-1:-1] = '{8'h22};
    byte a, b;
    {>>{f with [0:-1], a}} = 8'h77;
    {>>{n with [-1:-2], b}} = 8'h88;
    return {f[0], a, n[-1], b};
  endfunction

  localparam queue_t P = pack(0);
  localparam logic [31:0] U = unpack(0);
  byte f[0:0] = '{8'h11};
  byte n[-1:-1] = '{8'h22};
  byte a;
  byte q[$];
  int zero = 0, low = -1;

  initial begin
    $display("%0d %h %h", P.size(), P[0], P[1]);
    q = pack(zero);
    $display("%0d %h %h", q.size(), q[0], q[1]);
    q = {>>{f with [zero:low], n with [low:low - 1]}};
    $display("%0d", q.size());
    $display("%h %h", U, unpack(zero));
    {>>{f with [zero:low], a}} = 8'h99;
    $display("%h %h", f[0], a);
    {>>{f with [zero:zero], n with [low:low]}} = 16'h3344;
    $display("%h %h", f[0], n[-1]);
  end
endmodule
