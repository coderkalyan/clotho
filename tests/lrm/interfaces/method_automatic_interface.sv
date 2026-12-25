// 25.3, 13.3.1: a task in an interface declared automatic has storage for each call.
interface automatic bus;
  task hold(input int id);
    #10 $display("%0d: %0d", $time, id);
  endtask
endinterface

module caller #(parameter int ID = 0, parameter int T = 1)(bus p);
  initial #T p.hold(ID);
endmodule

module top;
  bus i();
  caller #(1, 1) a(.p(i));
  caller #(2, 6) b(.p(i));
endmodule
