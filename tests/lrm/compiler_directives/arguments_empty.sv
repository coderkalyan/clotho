// An empty or blank actual argument without a default is replaced by nothing
// (22.5.1). An empty $display argument prints one space (21.2.1).
`define D(x,y) $display("start", x, y, "end")
`define ONE(x) $display("<", x, ">")
module t;
  initial begin
    `D("1", "2");
    `D("1",);
    `D(, "2");
    `D( , );
    `ONE();
  end
endmodule
