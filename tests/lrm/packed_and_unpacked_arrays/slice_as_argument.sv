// 7.4.5, 7.7, 13.5: an indexed slice with a variable position is an array, and can be an
// input, output or inout actual.
module top;
  int q [0:7];
  int i;
  function automatic void show(input int v [2]);
    $display("input %0d %0d", v[0], v[1]);
  endfunction
  function automatic void set(output int v [2]);
    v = '{71, 72};
  endfunction
  function automatic void bump(inout int v [2]);
    v[0] += 1;
    v[1] += 2;
  endfunction
  initial begin
    for (int k = 0; k < 8; k++) q[k] = 10 + k;
    i = 4;
    show(q[i +: 2]);
    i = 1;
    set(q[i +: 2]);
    $display("output %0d %0d %0d %0d", q[0], q[1], q[2], q[3]);
    i = 3;
    bump(q[i -: 2]);
    $display("inout %0d %0d %0d %0d", q[1], q[2], q[3], q[4]);
  end
endmodule
