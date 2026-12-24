// 9.4.2 with 13.5.2: a change made to the variable, array element or property
// that was passed is a change of the ref argument that a task is waiting on.
class Item;
  logic b = 0;
endclass

module top;
  logic s = 0;
  logic m [2] = '{0, 0};
  Item o = new;

  task automatic wait_rise(ref logic r, input string what);
    @(posedge r) $display("%s at %0d", what, $time);
  endtask

  initial wait_rise(s, "variable");
  initial wait_rise(m[1], "array element");
  initial wait_rise(o.b, "property");

  initial begin
    #1 s = 1;
    #1 m[1] = 1;
    #1 o.b = 1;
  end
endmodule
