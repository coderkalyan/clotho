// 25.7.2: a module connected through a modport has access only to the
// subroutines that the modport imports.
interface bus;
  modport mp (import allowed);
  task allowed();
    $display("allowed");
  endtask
  task other();
    $display("other");
  endtask
endinterface

module user (bus.mp p);
  initial begin
    #1 p.allowed();
    p.other(); // illegal
  end
endmodule

module top;
  bus b();
  user u(.p(b));
endmodule
