// 23.6: a subroutine called through a path works on the instance the path names.
module counter;
  int total;

  task add(input int n);
    total = total + n;
  endtask

  function int get();
    return total;
  endfunction
endmodule

module top;
  int total = 100;
  counter a();
  counter b();

  initial begin
    a.add(1);
    b.add(2);
    b.add(3);
    $display("a %0d", a.get());
    $display("b %0d", b.get());
    $display("caller %0d", total);
  end
endmodule
