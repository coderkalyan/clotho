// The receiver of a call is evaluated once, also where the block names it again with a call or
// an assignment in its index, or with an index written otherwise (18.7).
module t;
  class C;
    rand bit [7:0] x;
  endclass

  C a[2];
  int calls, i;

  function C get();
    calls++;
    return a[0];
  endfunction

  function int at();
    calls++;
    return 1;
  endfunction

  initial begin
    foreach (a[k]) a[k] = new;
    void'(get().randomize() with { x == 3; });
    $display("get %0d x=%0d", calls, a[0].x);
    calls = 0;
    void'(a[at()].randomize() with { x == 4; });
    $display("index %0d x=%0d", calls, a[1].x);
    i = 0;
    void'(a[i++].randomize() with { x == 5; });
    $display("assignment %0d x=%0d", i, a[0].x);
  end
endmodule
