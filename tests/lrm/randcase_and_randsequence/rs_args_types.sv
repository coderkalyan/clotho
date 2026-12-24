// 18.17.7: arguments of a production have any type a task argument can have,
// and are passed by value.
module top;
  typedef int int_queue[$];

  class Box;
    int value;
  endclass

  Box box;
  int_queue numbers;

  initial begin
    box = new;
    box.value = 42;
    numbers.push_back(1);
    numbers.push_back(2);
    randsequence (main)
      main                     : text("add") text ratio(1.5) handle(box) list(numbers) ;
      text (string s = "done") : { $display("string: %s", s); } ;
      ratio (real r)           : { $display("real: %0.2f", r); } ;
      handle (Box h)           : { $display("handle: %0d", h.value); } ;
      list (int_queue q)       : {
                                   q.push_back(3);
                                   $display("queue: %0d elements, last %0d", q.size(), q[2]);
                                 } ;
    endsequence
    $display("queue of the caller: %0d elements", numbers.size());
  end
endmodule
