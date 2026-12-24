// 25.7: a prototype can leave out the names of the formal arguments.
interface bus;
  modport mp (import function int sub(int, int), task get(output int));
  function int sub(int a, int b);
    return a - b;
  endfunction
  task get(output int v);
    v = 42;
  endtask
endinterface

module user (bus.mp p);
  int v;
  initial begin
    #1 p.get(v);
    $display("sub=%0d get=%0d", p.sub(10, 3), v);
  end
endmodule

module top;
  bus i();
  user u(.p(i));
endmodule
