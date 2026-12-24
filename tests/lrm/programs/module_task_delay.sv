// 24.3.1, 24.5: a module task resumes in the region set of the thread that calls
// it, Active for a module and Reactive for a program, also when it is reached
// through a virtual method and a nested call.
module top;
  int q = 0;
  task automatic probe(string who);
    #5 $display("%s q=%0d", who, q);
  endtask
  class Base;
    virtual task run(string who);
    endtask
  endclass
  class Derived extends Base;
    virtual task run(string who);
      probe(who);
    endtask
  endclass
  Derived d;
  Base b;
  p u();
  initial begin
    d = new;
    b = d;
    b.run("module");
  end
  initial #5 q <= 7;
endmodule

program p;
  initial top.b.run("program");
endprogram
