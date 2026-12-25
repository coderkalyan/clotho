module top;
  int a = 1;
  int w = 10;
  task produce(output int o = a, inout int io = w);
    o = 3;
    io = io + 1;
  endtask
  initial begin : caller
    int a;
    int w;
    a = 20;
    w = 30;
    produce();
    $display("output: module %0d caller %0d", top.a, a);
    $display("inout: module %0d caller %0d", top.w, w);
  end
endmodule
