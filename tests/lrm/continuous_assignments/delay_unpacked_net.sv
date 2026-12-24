// A single delay applies to every member or element of an unpacked net.
module top;
  typedef struct {
    logic [3:0] x;
    logic [3:0] y;
  } pair_t;
  pair_t sv;
  logic [3:0] av [2];
  wire pair_t #5 sn = sv;
  wire [3:0] #5 an [2] = av;

  task show;
    $display("%0d struct  %0d %0d", $time, sn.x, sn.y);
    $display("%0d array   %0d %0d", $time, an[0], an[1]);
  endtask

  initial begin
    sv.x = 4'd1; sv.y = 4'd2; av[0] = 4'd5; av[1] = 4'd6;
    #20 sv.x = 4'd3; sv.y = 4'd4; av[0] = 4'd7; av[1] = 4'd8;
    #4 show;
    #2 show;
  end
endmodule
