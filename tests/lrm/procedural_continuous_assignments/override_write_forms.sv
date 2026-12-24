// 10.6.1, 10.6.2: every form of procedural write to a forced or assigned variable is
// overridden, and lands again afterwards. Each variable is written in one form only. The
// write through a ref argument is in override_ref_argument.
// The columns are: forced, released, assigned, deassigned.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;

  logic [7:0] nbs, bsel, psel, add, inc, cat, out, post, pre;
  pair_t mem;
  logic [1:0][3:0] arr, nbarr;
  logic [3:0] other;
  logic [7:0] y, z;
  logic [7:0] seen [0:3][0:14];

  task automatic give(output logic [7:0] o);
    o = 8'h3c;
  endtask

  task write_all(input int phase, input logic [3:0] n);
    nbs[3:0] <= 4'h1;
    nbarr[0] <= 4'h1;
    bsel[1] = 1'b1;
    psel[7:4] = 4'h1;
    add += 8'h03;
    inc++;
    {other, cat} = {n, 8'h11};
    mem.hi = 4'h1;
    arr[1] = 4'h1;
    give(out);
    y = post++;
    z = ++pre;
    #1;
    seen[phase][0] = nbs;
    seen[phase][1] = nbarr;
    seen[phase][2] = bsel;
    seen[phase][3] = psel;
    seen[phase][4] = add;
    seen[phase][5] = inc;
    seen[phase][6] = cat;
    seen[phase][7] = mem;
    seen[phase][8] = arr;
    seen[phase][9] = out;
    seen[phase][10] = post;
    seen[phase][11] = pre;
    seen[phase][12] = {4'h0, other};
    seen[phase][13] = y;
    seen[phase][14] = z;
  endtask

  task show(input string label, input int i);
    $display("%s: %h %h %h %h", label, seen[0][i], seen[1][i], seen[2][i], seen[3][i]);
  endtask

  initial begin
    force nbs = 8'ha5; force nbarr = 8'ha5; force bsel = 8'ha5; force psel = 8'ha5;
    force add = 8'ha5; force inc = 8'ha5; force cat = 8'ha5; force mem = 8'ha5;
    force arr = 8'ha5; force out = 8'ha5; force post = 8'ha5; force pre = 8'ha5;
    #1 write_all(0, 4'h3);
    release nbs; release nbarr; release bsel; release psel;
    release add; release inc; release cat; release mem;
    release arr; release out; release post; release pre;
    #1 write_all(1, 4'h4);
    assign nbs = 8'ha5; assign nbarr = 8'ha5; assign bsel = 8'ha5; assign psel = 8'ha5;
    assign add = 8'ha5; assign inc = 8'ha5; assign cat = 8'ha5; assign mem = 8'ha5;
    assign arr = 8'ha5; assign out = 8'ha5; assign post = 8'ha5; assign pre = 8'ha5;
    #1 write_all(2, 4'h5);
    deassign nbs; deassign nbarr; deassign bsel; deassign psel;
    deassign add; deassign inc; deassign cat; deassign mem;
    deassign arr; deassign out; deassign post; deassign pre;
    #1 write_all(3, 4'h6);

    show("nonblocking part-select", 0);
    show("nonblocking packed array element", 1);
    show("bit-select", 2);
    show("part-select", 3);
    show("+=", 4);
    show("++ statement", 5);
    show("in a concatenation", 6);
    show("packed structure member", 7);
    show("packed array element", 8);
    show("output argument", 9);
    show("v++ in an expression", 10);
    show("++v in an expression", 11);
    show("rest of the concatenation", 12);
    show("value of v++", 13);
    show("value of ++v", 14);
  end
endmodule
