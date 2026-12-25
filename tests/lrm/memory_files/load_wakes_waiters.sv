// 21.4, 9.4.2: a load assigns the words, so whatever waits on one of them
// wakes. A second load of the same values changes nothing and wakes nothing.
module test;
  logic [7:0] mem [0:1] = '{default: 8'h00};
  logic [7:0] grid [0:1][0:1] = '{default: 8'h00};
  wire [7:0] assigned = mem[1];
  logic [7:0] combined;
  int mem_events, row_events;
  bit waited;
  int fd;

  always_comb combined = mem[1];
  always @(mem[1]) mem_events++;
  always @(grid[1][0]) row_events++;
  initial begin
    wait (mem[1] == 8'h22);
    waited = 1;
  end

  initial begin
    fd = $fopen("memory_files_load_wakes_waiters.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    #1;
    $readmemh("memory_files_load_wakes_waiters.txt", mem);
    $readmemh("memory_files_load_wakes_waiters.txt", grid[1]);
    #1;
    $display("continuous assignment: %h", assigned);
    $display("always_comb: %h", combined);
    $display("wait: %b", waited);
    $display("event control: %0d", mem_events);
    $display("event control on a row loaded alone: %0d", row_events);
    $readmemh("memory_files_load_wakes_waiters.txt", mem);
    $readmemh("memory_files_load_wakes_waiters.txt", grid[1]);
    #1;
    $display("same values again: %0d %0d", mem_events, row_events);
  end
endmodule
