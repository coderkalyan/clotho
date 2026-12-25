// 21.4, 21.4.1: start and finish addresses and addresses in the file work for
// a dynamic array and for a queue, here one built from both ends.
module test;
  logic [7:0] d [];
  logic [7:0] q [$];
  int fd;

  task clear();
    for (int i = 0; i < 4; i++) begin
      d[i] = 8'hee;
      q[i] = 8'hee;
    end
  endtask

  task show(input string label);
    $display("dynamic %s: %h %h %h %h", label, d[0], d[1], d[2], d[3]);
    $display("queue %s: %h %h %h %h", label, q[0], q[1], q[2], q[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_container_addresses.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    fd = $fopen("memory_files_container_addresses_at.txt", "w");
    $fdisplay(fd, "@2 44 55");
    $fclose(fd);
    d = new[4];
    repeat (2) q.push_back(8'hee);
    repeat (2) q.push_front(8'hee);
    clear();
    $readmemh("memory_files_container_addresses.txt", d, 1, 3);
    $readmemh("memory_files_container_addresses.txt", q, 1, 3);
    show("1 to 3");
    clear();
    $readmemh("memory_files_container_addresses.txt", d, 3, 1);
    $readmemh("memory_files_container_addresses.txt", q, 3, 1);
    show("3 to 1");
    clear();
    $readmemh("memory_files_container_addresses_at.txt", d);
    $readmemh("memory_files_container_addresses_at.txt", q);
    show("file address 2");
  end
endmodule
