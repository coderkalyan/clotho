// 23.11: with an instance list, bind inserts the instance only into the listed instances.
module tgt #(parameter int ID = 0);
  int id = ID;
endmodule

module mon(input integer id);
  initial begin
    #1;
    #id $display("bound into %0d", id);
  end
endmodule

module top;
  tgt #(1) a();
  tgt #(2) b();
  tgt #(3) c();
endmodule

bind tgt : top.a, top.c mon chk(id);
