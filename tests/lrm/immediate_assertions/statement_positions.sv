// 16.3: an immediate assertion can stand wherever a procedural statement can. In a method, its
// expression and its action use the members of the object.
module top;
  class C;
    int lim;
    function void check(int v);
      assert (v < lim) else $display("method %0d %0d", v, lim);
    endfunction
  endclass
  C c3, c10;
  logic a = 0;
  logic clk = 0;
  task t();
    assert (a) else $display("task");
  endtask
  function void f();
    assert (a) else $display("function");
  endfunction
  initial assert (a) else $display("initial");
  always @(posedge clk) assert (a) else $display("always");
  final assert (a) else $display("final");
  initial begin
    #1;
    t();
    f();
    c3 = new;
    c3.lim = 3;
    c10 = new;
    c10.lim = 10;
    c3.check(5);
    c10.check(5);
    for (int i = 0; i < 2; i++) assert (a) else $display("for %0d", i);
    case (a)
      1'b0: assert (a) else $display("case");
      default: $display("default");
    endcase
    fork
      assert (a) else $display("fork");
    join
    #1 clk = 1;
    #1 $finish;
  end
endmodule
