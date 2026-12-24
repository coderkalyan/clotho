// 9.7: the process class cannot be extended.
class job extends process;
  int id;
endclass

module t;
  initial $display("done");
endmodule
