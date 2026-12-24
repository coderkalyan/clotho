// 8.6: a method reads and writes the properties of the object it is called
// on, also through another method it calls by its plain name.
class Counter;
  int count;
  function void add(int n);
    count = count + n;
  endfunction
  function int add_twice(int n);
    add(n);
    add(n);
    return count;
  endfunction
endclass

module top;
  int count = 100;
  Counter a, b;
  initial begin
    a = new;
    b = new;
    a.add(1);
    b.add(10);
    $display("%0d %0d", a.count, b.count);
    $display("%0d", a.add_twice(3));
    $display("%0d %0d %0d", a.count, b.count, count);
  end
endmodule
