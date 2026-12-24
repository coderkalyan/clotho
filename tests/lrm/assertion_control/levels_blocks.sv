// 20.11, 21.7.1.2: only instances count as levels. Level 1 of a module or block covers everything in
// it, nested blocks included, except instances. Levels do not apply to a named assertion.
module leaf(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;
endmodule

module top;
  bit clk, named_ran, generate_ran, nested_ran;

  always @(posedge clk) begin : p
    a1: assert (1'b1) named_ran = 1;
  end

  if (1) begin : g
    a2: assert property (@(posedge clk) 1'b1) generate_ran = 1;

    if (1) begin : inner
      a3: assert property (@(posedge clk) 1'b1) nested_ran = 1;
    end

    leaf u_leaf(clk);
  end

  task run(string what);
    named_ran = 0;
    generate_ran = 0;
    nested_ran = 0;
    g.u_leaf.ran = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: named %0d, generate %0d, nested %0d, leaf %0d", what,
             named_ran, generate_ran, nested_ran, g.u_leaf.ran);
  endtask

  initial begin
    $assertoff(1, top);
    run("levels 1 of module");
    $asserton;
    $assertoff(2, top);
    run("levels 2 of module");
    $asserton;
    $assertoff(1, top.g);
    run("levels 1 of block");
    $asserton;
    $assertoff(1, top.g.u_leaf.a1);
    run("levels 1 and assertion");
  end
endmodule
