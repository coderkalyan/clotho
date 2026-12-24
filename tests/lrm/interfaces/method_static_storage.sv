// 25.7.1, 13.3: callers of one instance share a static task; another instance has its own.
interface bus;
  task hold(input int id);
    #10 $display("%0d: %0d", $time, id);
  endtask
endinterface

module caller #(parameter int ID = 0, parameter int T = 1)(bus p);
  initial #T p.hold(ID);
endmodule

module top;
  bus i();
  bus j();
  caller #(1, 1) a(.p(i));
  caller #(3, 3) c(.p(j));
  caller #(2, 6) b(.p(i));
endmodule
