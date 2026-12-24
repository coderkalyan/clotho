// 21.5.3, 7.4: no addresses are written for a fixed-size array, a dynamic array
// or a queue, even when the first word is not at the lowest address. Comments
// are skipped in the search, since a file for $readmemh may have them.
module test;
  logic [7:0] fixed [7:4] = '{8'h77, 8'h66, 8'h55, 8'h44};
  logic [7:0] d [];
  logic [7:0] q [$];
  logic [7:0] back [0:3];

  function automatic int count_addresses(input string name);
    int fd, c, prev, state, n;
    fd = $fopen(name, "r");
    c = $fgetc(fd);
    while (c != -1) begin
      case (state)
        0: begin
          if (prev == "/" && c == "/") state = 1;
          else if (prev == "/" && c == "*") begin
            state = 2;
            c = 0;
          end
          else if (c == "@") n++;
        end
        1: if (c == "\n") state = 0;
        2: if (prev == "*" && c == "/") begin
          state = 0;
          c = 0;
        end
      endcase
      prev = c;
      c = $fgetc(fd);
    end
    $fclose(fd);
    return n;
  endfunction

  task check(input string kind, input string name);
    back = '{default: 8'hee};
    $readmemh(name, back);
    $display("%s: addresses %0d, words %h %h %h %h", kind, count_addresses(name),
             back[0], back[1], back[2], back[3]);
  endtask

  initial begin
    $writememh("memory_files_write_no_addresses_fixed.txt", fixed, 5, 6);
    check("fixed", "memory_files_write_no_addresses_fixed.txt");
    d = new[3];
    for (int i = 0; i < 3; i++) d[i] = 8'h11 << i;
    $writememh("memory_files_write_no_addresses_dynamic.txt", d);
    check("dynamic", "memory_files_write_no_addresses_dynamic.txt");
    q.push_back(8'h22);
    q.push_back(8'h33);
    q.push_front(8'h11);
    $writememh("memory_files_write_no_addresses_queue.txt", q);
    check("queue", "memory_files_write_no_addresses_queue.txt");
  end
endmodule
