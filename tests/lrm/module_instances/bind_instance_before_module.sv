// 23.11: where the target name is both an instance and a module, bind inserts into the
// instance only.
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
  tgt #(1) other();
  tgt #(2) tgt();
  bind tgt mon chk(id);
endmodule
