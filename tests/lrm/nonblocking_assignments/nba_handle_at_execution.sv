// 10.4.2: a class handle in the target is evaluated when the statement executes;
// the update goes to the object it referred to then.
module top;
  class C;
    int x;
  endclass

  C first, second, p;

  initial begin
    first = new;
    second = new;
    p = first;
    p.x <= 5;
    p = second;
    #1 $display("first=%0d second=%0d", first.x, second.x);
  end
endmodule
