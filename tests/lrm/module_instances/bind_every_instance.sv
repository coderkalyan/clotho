// 23.11: without an instance list, bind inserts the instance into every instance of the
// target module in the design: 1 is beside the bind, 2 is a level below, 3 and 4 are in a
// generate loop, 5 and 6 are an array of instances.
module tgt #(parameter int ID = 0);
  int id = ID;
endmodule

module mid;
  tgt #(2) c();
endmodule

module mon(input integer id);
  initial begin
    #1;
    #id $display("bound into %0d", id);
  end
endmodule

module top;
  tgt #(1) a();
  mid m();
  for (genvar i = 0; i < 2; i++) begin : g
    tgt #(i + 3) u();
  end
  tgt arr[1:0]();
  initial begin
    arr[1].id = 5;
    arr[0].id = 6;
  end
  bind tgt mon chk(id);
endmodule
