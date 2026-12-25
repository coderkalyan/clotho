// 8.13: an inherited member is found before a name of the scope around the class.
module t;
  int x = 100;

  function automatic int f();
    return 200;
  endfunction

  class A;
    int x = 1;
    function int f();
      return 2;
    endfunction
  endclass

  class B extends A;
    function int read();
      return x;
    endfunction
    function int call();
      return f();
    endfunction
  endclass

  initial begin
    B b;
    b = new;
    $display("property %0d", b.read());
    $display("method %0d", b.call());
    $display("outer %0d %0d", x, f());
  end
endmodule
