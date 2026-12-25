// 10.4.2, 13.3.2: a local of an automatic task is automatic without the keyword.
module top;
  task automatic t;
    int a;
    a <= 1;
  endtask

  initial t();
endmodule
