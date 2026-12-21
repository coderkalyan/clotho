`timescale 1ns/1ps

// Functions (static and automatic, recursive), a task with output arguments, tasks
// that consume time, a function's return used in a continuous assignment, and the
// $display formats a testbench uses.
module tb;
  function automatic int fact(int n);
    return n <= 1 ? 1 : n * fact(n - 1);
  endfunction

  function automatic logic [7:0] reverse(logic [7:0] v);
    for (int i = 0; i < 8; i++) reverse[i] = v[7 - i];
  endfunction

  task split(input logic [15:0] w, output logic [7:0] hi, output logic [7:0] lo);
    hi = w[15:8];
    lo = w[7:0];
  endtask

  function int count_ones(input logic [31:0] v);
    int n;
    n = 0;
    foreach (v[i]) n += v[i];
    return n;
  endfunction

  logic p = 0;
  task automatic pulse(input int width);
    p = 1;
    #(width) p = 0;
  endtask

  logic [7:0] in = 8'b1100_1010;
  wire  [7:0] rev = reverse(in);
  logic [7:0] hi, lo;
  real        r = 3.0625;

  initial begin
    for (int i = 0; i <= 10; i++) $display("fact(%0d) = %0d", i, fact(i));
    #1 $display("reverse(%b) = %b", in, rev);
    in = 8'b0000_0001;
    #1 $display("reverse(%b) = %b", in, rev);
    split(16'hBEEF, hi, lo);
    $display("split: %h %h", hi, lo);
    $display("ones: %0d %0d", count_ones(32'hF0F0_0001), count_ones('1));
    fork
      pulse(3);
      begin #1 $display("%0t pulse high: %b", $time, p); #3 $display("%0t pulse low: %b", $time, p); end
    join
    $display("%d|%0d|%5d|%-5d|%h|%o|%b", 42, 42, 42, 42, 8'd42, 8'd42, 4'd10);
    $display("%d|%h|%b", 8'bx0x1_0101, 8'bz0z0_1111, 4'b1x0z);
    $display("%s|%c|%t|%0t", "text", 8'd65, $time, $time);
    $display("%f|%.2f|%e|%g", r, r, r, r);
    $display("%m");
    $finish;
  end
endmodule
