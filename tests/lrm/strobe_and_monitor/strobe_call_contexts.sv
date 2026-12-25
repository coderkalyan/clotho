// $strobe behaves the same from each kind of procedure, a task, a function and a forked process.
module top;
  int a, y, q, n, t, f, k;
  bit clk;

  always_comb begin
    if (a != 0) $strobe("always_comb y=%0d", y);
    y = a + 1;
  end

  always_ff @(posedge clk) begin
    q <= q + 1;
    $strobe("always_ff q=%0d", q);
  end

  always @(negedge clk) begin
    $strobe("always n=%0d", n);
    n <= n + 1;
  end

  task automatic show_task;
    $strobe("task t=%0d", t);
    t <= 5;
  endtask

  function void show_function;
    $strobe("function f=%0d", f);
    f = 6;
  endfunction

  initial begin
    #10 a = 1;
    #10 clk = 1;
    #10 clk = 0;
    #10 show_task;
    #10 show_function;
    #10 fork
      begin
        $strobe("fork k=%0d", k);
        k <= 7;
      end
    join_none
    #10 $finish;
  end
endmodule
