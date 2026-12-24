module top;
  class C;
    function int get();
      return 8;
    endfunction
  endclass
  C c = new;
  int x;
  task no_arguments;
    $display("task");
  endtask
  function void void_function();
    $display("void function");
  endfunction
  task all_defaults(int a = 5);
    $display("a=%0d", a);
  endtask
  initial begin
    no_arguments;
    void_function;
    all_defaults;
    x = c.get;
    $display("x=%0d", x);
  end
endmodule
