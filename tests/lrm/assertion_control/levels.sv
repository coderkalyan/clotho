// 20.11, 21.7.1.2: levels count from the named scope: 0 reaches every instance below it, 1 only the
// scope itself, 2 also the instances directly in it.
module sub(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;
endmodule

module leaf(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  sub u_sub(clk);
endmodule

module mid(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  leaf u_leaf(clk);
endmodule

module top;
  bit clk, ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  mid u_mid(clk);

  task run(string what);
    ran = 0;
    u_mid.ran = 0;
    u_mid.u_leaf.ran = 0;
    u_mid.u_leaf.u_sub.ran = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: top %0d, mid %0d, leaf %0d, sub %0d", what,
             ran, u_mid.ran, u_mid.u_leaf.ran, u_mid.u_leaf.u_sub.ran);
  endtask

  initial begin
    $assertoff(0, top.u_mid);
    run("levels 0 off");
    $asserton;
    $assertoff(1, top.u_mid);
    run("levels 1 off");
    $asserton;
    $assertoff(2, top.u_mid);
    run("levels 2 off");
  end
endmodule
