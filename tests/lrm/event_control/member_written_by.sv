// 9.4.2: a change of a property is an event whatever writes it, also where no
// assignment statement names it.
class Item;
  int x;
endclass

module top;
  Item a = new;
  Item b = new;

  task set(output int value);
    value = 3;
  endtask

  always @(a.x) $display("$sscanf at %0d", $time);
  always @(b.x) $display("task output at %0d", $time);

  initial begin
    #1 void'($sscanf("5", "%d", a.x));
    #1 set(b.x);
  end
endmodule
