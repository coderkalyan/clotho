// 18.12: in a method, a property of the class can be an argument of
// std::randomize. The hooks of the class do not run, as they do in the class
// method randomize(x), called without std::.
module top;
  class C;
    rand int x;
    int      hooks;

    function void pre_randomize();
      hooks++;
    endfunction

    function void post_randomize();
      hooks++;
    endfunction

    function void run();
      int ok, failed, seen_1, seen_0;
      repeat (100) begin
        if (std::randomize(x) != 1) failed++;
        seen_1 |= x;
        seen_0 |= ~x;
      end
      $display("with std::: failed=%0d hooks=%0d", failed, hooks);
      $display("bits seen 1: %h, seen 0: %h", seen_1, seen_0);
      hooks = 0;
      ok = randomize(x);
      $display("without std::: ok=%0d hooks=%0d", ok, hooks);
    endfunction
  endclass

  C o;

  initial begin
    o = new;
    o.run();
  end
endmodule
