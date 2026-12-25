// 35.7, 35.8: a task is exported with "task", not with "function".
module t;
  task run(input int a); endtask
  export "DPI-C" function run;
  initial $display("illegal");
endmodule
