// 7.10, 11.2.2: queues of queues are compared by their elements, which are queues;
// the same numbers divided differently are not equal.
module top;
  int a[$][$] = '{ '{1}, '{2, 3} };
  int b[$][$] = '{ '{1}, '{2, 3} };
  int c[$][$] = '{ '{1, 2}, '{3} };

  initial begin
    $display("same %0d", a == b);
    $display("divided differently %0d", a == c);
  end
endmodule
