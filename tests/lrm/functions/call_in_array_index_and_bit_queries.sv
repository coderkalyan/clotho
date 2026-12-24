// 13.4.2, 20.9: a call in the index of an unpacked array or in the argument of
// $countones runs each time the expression is evaluated, also when a loop evaluates
// the same one again. The comments give the value of each call.
module top;
  int a [0:7];

  function int tick();
    int n;
    n++;
    return n;
  endfunction

  initial begin
    foreach (a[i]) a[i] = i * 10;
    $display("read %0d", a[tick()]);                 // 1
    $display("read %0d", a[tick()]);                 // 2
    a[tick()] = -1;                                  // 3
    for (int i = 0; i < 3; i++) a[tick()] = 99;      // 4, 5, 6
    $display("written once %0d", a[3]);
    $display("written in loop %0d %0d %0d", a[4], a[5], a[6]);
    $display("not written %0d", a[7]);
    $display("countones %0d", $countones(tick()));   // 7
    $display("countones %0d", $countones(tick()));   // 8
  end
endmodule
