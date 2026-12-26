// 18.6.2, 18.12: pre_randomize() of an object behind a handle argument is called
// before any variable of the call has a new value, whichever side of the handle it
// is written on, and post_randomize() after all of them have theirs. A correct
// simulator fails with probability below 3 * 2**-64.
module top;
  longint a, b;
  longint pre_a, pre_b, post_a, post_b;

  class C;
    rand longint v;
    function void pre_randomize();
      pre_a = a;
      pre_b = b;
      a = 0;
    endfunction
    function void post_randomize();
      post_a = a;
      post_b = b;
    endfunction
  endclass

  C c = new;

  initial begin
    a = 5;
    b = 7;
    void'(std::randomize(a, c, b));
    $display("pre saw the old values: %0d %0d", pre_a == 5, pre_b == 7);
    $display("assigned after the hook wrote: %0d %0d", a != 0, b != 7);
    $display("post saw the new values: %0d %0d", post_a == a, post_b == b);
  end
endmodule
