module top;
  int g;
  task automatic watch(input int v);
    g = v;
    $monitor("value %0d", v);
  endtask
  initial watch(3);
endmodule
