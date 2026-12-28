// What a process reads in an inline block it is sensitive to, or waits on, as for any
// other expression of its body (9.2.2.2.1, 9.4.2.2, 9.4.3, 18.7): variables of the caller,
// also through a function, and properties of the object of the call.
module t;
  class C;
    rand bit [7:0] x;
    bit [7:0] lim;
    task run();
      wait (randomize() with { x < lim; x > 8'd8; });
      $display("method: woke at %0t, x = %0d", $time, x);
    endtask
  endclass

  C comb = new, star = new, func = new, state = new;
  C waits = new, prop = new, own = new;
  bit [7:0] sel = 1, waited = 0;
  bit [7:0] from_comb, from_star, from_func, from_state;
  int ok;

  function automatic int draw();
    return func.randomize() with { x == sel; };
  endfunction

  always_comb begin
    void'(comb.randomize() with { x == sel; });
    from_comb = comb.x;
  end
  always @* begin
    void'(star.randomize() with { x == sel; });
    from_star = star.x;
  end
  always_comb begin
    ok = draw();
    from_func = func.x;
  end
  always @* begin
    void'(state.randomize() with { x == lim; });
    from_state = state.x;
  end

  initial begin
    wait (waits.randomize() with { x == waited; waited == 7; });
    $display("caller's: woke at %0t, x = %0d", $time, waits.x);
  end
  initial begin
    wait (prop.randomize() with { x < lim; x > 8'd5; });
    $display("object's: woke at %0t, x = %0d", $time, prop.x);
  end
  initial own.run();

  initial begin
    #1 $display("comb %0d, star %0d, function %0d", from_comb, from_star, from_func);
    sel = 7;
    #1 $display("comb %0d, star %0d, function %0d", from_comb, from_star, from_func);
    waited = 7;
    #1 state.lim = 5;
    #1 $display("object's in @*: %0d", from_state);
    prop.lim = 7;
    #1 own.lim = 10;
    #1 $finish;
  end
endmodule
