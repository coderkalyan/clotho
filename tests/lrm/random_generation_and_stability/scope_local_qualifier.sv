// 18.12, 18.7.1: local:: is legal in the constraints of a scope randomize and
// names the scope that contains the call.
module top;
  class C;
    int p = 6;

    function void run();
      int v, ok;
      ok = std::randomize(v) with { v == local::p + 1; };
      $display("in a method: ok=%0d v=%0d", ok, v);
    endfunction
  endclass

  C   o;
  int a, ok;
  int b = 3;

  initial begin
    ok = std::randomize(a) with { a == local::b + 1; };
    $display("in a module: ok=%0d a=%0d", ok, a);
    o = new;
    o.run();
  end
endmodule
