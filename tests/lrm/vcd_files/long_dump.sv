`timescale 1ns/1ns

package vcd;  // checks a dump in which the only variable equals the time in ns
  int changes;  // number of value changes
  int wrong;    // those that are out of order or do not equal their time

  function automatic void scan(string file);
    string tok, id;
    longint n, fs, now, val;
    int fd;
    fd = $fopen(file, "r");
    if (fd == 0) begin $display("no file %s", file); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$timescale": begin
          void'($fscanf(fd, "%d%s", n, id));
          fs = n * (id == "ns" ? 1000000 : id == "ps" ? 1000 : id == "fs" ? 1 : 0);
          void'($fscanf(fd, "%s", tok));
        end
        "$date", "$version", "$comment", "$scope", "$upscope", "$var", "$enddefinitions":
          while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") ;
        default:
          if (tok[0] == "#") begin
            void'($sscanf(tok, "#%d", n));
            now = n * fs / 1000000;
          end else if (tok[0] == "b" || tok[0] == "B") begin
            void'($sscanf(tok.substr(1, tok.len() - 1), "%b", val));
            void'($fscanf(fd, "%s", id));
            if (val != changes || val != now) wrong++;
            changes++;
          end
      endcase
    $fclose(fd);
  endfunction
endpackage

// A dump of many changes holds all of them, in order.
module t;
  logic [31:0] n = 0;
  initial begin
    $dumpfile("vcd_files_long_dump.vcd");
    $dumpvars(0, t);
    repeat (2000) #1 n = n + 1;
    #1 $dumpflush;
    vcd::scan("vcd_files_long_dump.vcd");
    $display("changes: %0d", vcd::changes);
    $display("wrong: %0d", vcd::wrong);
  end
endmodule
