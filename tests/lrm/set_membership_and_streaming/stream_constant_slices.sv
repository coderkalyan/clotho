// 11.4.14.2: a stream is cut into blocks of the slice size from its right end, so a block can
// end inside an operand or an element. A stream evaluated as a constant and the same stream
// evaluated at run time give the same bits.
module top;
  typedef byte three_t[3];
  typedef byte queue_t[$];

  function automatic logic [15:0] two(int k);
    logic [7:0] a = 8'h12, c = 8'h34;
    return {<<5{a, c}};
  endfunction
  function automatic logic [23:0] three(int k);
    logic [7:0] a = 8'h12, c = 8'h34, d = 8'h56;
    return {<<5{a, c, d}};
  endfunction
  function automatic logic [31:0] four(int k);
    logic [7:0] a = 8'h12, c = 8'h34, d = 8'h56, e = 8'h78;
    return {<<12{a, c, d, e}};
  endfunction
  function automatic logic [23:0] array(int k);
    three_t a = '{8'h12, 8'h34, 8'h56};
    return {<<12{a}};
  endfunction
  function automatic logic [39:0] queued(int k);
    queue_t q = '{8'h02, 8'h11, 8'h22, 8'h33, 8'h44};
    return {<<12{q}};
  endfunction
  function automatic logic [15:0] into(int k);
    logic [7:0] x[2] = '{8'h12, 8'h34};
    logic [15:0] a;
    {<<5{a}} = x;
    return a;
  endfunction
  function automatic logic [19:0] unknown(int k);
    logic [12:0] a = 13'b1x0z11x0zz101;
    logic [6:0] c = 7'b01x10z1;
    return {<<3{a, c}};
  endfunction
  function automatic logic [19:0] unknown_into(int k);
    logic [19:0] a;
    {<<7{a}} = 20'b1x0z11x0zz10101x10z1;
    return a;
  endfunction
  function automatic string counted(int k);
    queue_t src = '{8'h02, 8'h11, 8'h22, 8'h33, 8'h44};
    byte n;
    shortint s[$];
    {<<3{n, s}} = {>>{src}};
    return $sformatf("%0d %0d %0d", n, s[0], s[1]);
  endfunction

  localparam logic [15:0] P_two = two(0);
  localparam logic [23:0] P_three = three(0);
  localparam logic [31:0] P_four = four(0);
  localparam logic [23:0] P_array = array(0);
  localparam logic [39:0] P_queued = queued(0);
  localparam logic [15:0] P_into = into(0);
  localparam logic [19:0] P_unknown = unknown(0);
  localparam logic [19:0] P_unknown_into = unknown_into(0);
  localparam string P_counted = counted(0);
  int k;

  initial begin
    $display("two %h %h", P_two, two(k));
    $display("three %h %h", P_three, three(k));
    $display("four %h %h", P_four, four(k));
    $display("array %h %h", P_array, array(k));
    $display("queued %h %h", P_queued, queued(k));
    $display("into %h %h", P_into, into(k));
    $display("unknown %b %b", P_unknown, unknown(k));
    $display("unknown_into %b %b", P_unknown_into, unknown_into(k));
    $display("counted %s %s", P_counted, counted(k));
  end
endmodule
