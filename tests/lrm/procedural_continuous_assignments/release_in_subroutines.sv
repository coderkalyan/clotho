// 13.4.4, 10.6.2: a release does not block, so functions and methods may execute it. A
// function of a module acts on the nets of the instance it is called in, and its release
// is visible in the next statement, also on a net with a delay.
module child (input logic [3:0] d);
  wire [3:0] w;
  wire [3:0] #2 slow;

  assign w = d;
  assign slow = d;

  function void free();
    release w;
    release slow;
  endfunction
endmodule

module top;
  logic [3:0] a = 4'd5;
  wire [3:0] n;

  assign n = a;

  child u0 (.d(4'b0001));
  child u1 (.d(4'b0110));

  class releaser;
    function void go();
      release n;
    endfunction
  endclass

  releaser r;

  task show(input string label);
    $display("%s: %b %b, with a delay %b %b", label, u0.w, u1.w, u0.slow, u1.slow);
  endtask

  initial begin
    #5 force u0.w = 4'b1111;
    force u0.slow = 4'b1111;
    force u1.w = 4'b1111;
    force u1.slow = 4'b1111;
    #1 show("both forced");
    u0.free();
    show("first released");
    u1.free();
    show("second released");

    force n = 4'd9;
    #1 $display("net forced: %0d", n);
    r = new;
    r.go();
    $display("net released by a class method: %0d", n);
  end
endmodule
