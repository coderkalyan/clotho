module top;
  typedef int pair_t [2];
  localparam int P [2] = {8'd200 + 8'd100, '1};
  logic [7:0] a;
  logic [7:0] b;
  int q [$];
  int r [2];

  function automatic void show(int v [1]);
    $display("argument: %0d", v[0]);
  endfunction

  function automatic pair_t give();
    return {a + b, '1};
  endfunction

  initial begin
    a = 8'd200;
    b = 8'd100;
    begin
      automatic int f [2] = {a + b, '1};
      automatic int d [] = {~a};
      $display("fixed: %0d %0d", f[0], f[1]);
      $display("dynamic: %0d", d[0]);
    end
    q = {a + b, '1};
    $display("queue: %0d %0d", q[0], q[1]);
    r = give();
    $display("return: %0d %0d", r[0], r[1]);
    show({a + b});
    $display("parameter: %0d %0d", P[0], P[1]);
    $finish;
  end
endmodule
